/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS kernel
 * PURPOSE:          NtUserCallXxx call stubs
 * FILE:             win32ss/user/ntuser/simplecall.c
 * PROGRAMERS:       Ge van Geldorp (ge@gse.nl)
 *                   Katayama Hirofumi MZ (katayama.hirofumi.mz@gmail.com)
 */

#include <win32k.h>
#include "dcomposition.h"
#include <libernt/dwmframe.h>
#include <libernt/monitordpi.h>
#include <libernt/usertouch.h>
#include <libernt/windowrefit.h>
#include <libernt/wtssession.h>

DBG_DEFAULT_CHANNEL(UserMisc);

C_ASSERT(DWM_ROUTINE_ATTACH == ONEPARAM_ROUTINE_DWMATTACH);
C_ASSERT(DWM_ROUTINE_GETFRAME == ONEPARAM_ROUTINE_DWMGETFRAME);
C_ASSERT(DWM_ROUTINE_ISENABLED == ONEPARAM_ROUTINE_DWMISENABLED);
C_ASSERT(DWM_ROUTINE_OPENSURFACE == ONEPARAM_ROUTINE_DWMOPENSURFACE);
C_ASSERT(DWM_ROUTINE_DXSURFACE == ONEPARAM_ROUTINE_DWMDXSURFACE);
C_ASSERT(DWM_ROUTINE_SETBLUR == ONEPARAM_ROUTINE_DWMSETBLUR);
C_ASSERT(DWM_ROUTINE_SETGPUOUTPUT == ONEPARAM_ROUTINE_DWMSETGPUOUTPUT);
C_ASSERT(DWM_ROUTINE_FLUSH == ONEPARAM_ROUTINE_DWMFLUSH);
C_ASSERT(DWM_ROUTINE_PRESENTED == ONEPARAM_ROUTINE_DWMPRESENTED);
C_ASSERT(DWM_ROUTINE_DCOMP == ONEPARAM_ROUTINE_DWMDCOMP);
C_ASSERT(DWM_ROUTINE_CHROME == ONEPARAM_ROUTINE_DWMCHROME);
C_ASSERT(DWM_ROUTINE_CLOAK == TWOPARAM_ROUTINE_DWMCLOAK);

BOOL FASTCALL
co_IntRegisterLogonProcess(HANDLE ProcessId, BOOL Register)
{
    NTSTATUS Status;
    PEPROCESS Process;
    PUSER_SESSION Session;

    if (ProcessId != PsGetCurrentProcessId() ||
        !SeSinglePrivilegeCheck(RtlConvertLongToLuid(SE_TCB_PRIVILEGE), UserMode))
    {
        EngSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    Status = PsLookupProcessByProcessId(ProcessId, &Process);
    if (!NT_SUCCESS(Status))
    {
        EngSetLastError(RtlNtStatusToDosError(Status));
        return FALSE;
    }

    ProcessId = PsGetProcessId(Process);
    Session = UserGetProcessSession(Process);

    ObDereferenceObject(Process);

    if (!Session)
        return FALSE;

    if (Register)
    {
        /* Register the logon process */
        if (Session->LogonPid != 0)
            return FALSE;

        Session->LogonPid = ProcessId;
    }
    else
    {
        /* Deregister the logon process */
        if (Session->LogonPid != ProcessId)
            return FALSE;

        Session->LogonPid = 0;
    }

    return TRUE;
}

/*
 * @unimplemented
 */
DWORD_PTR
APIENTRY
NtUserCallNoParam(DWORD Routine)
{
    DWORD_PTR Result = 0;

    TRACE("Enter NtUserCallNoParam\n");

    if (Routine == NOPARAM_ROUTINE_USERPWRCALLOUTWORKER)
    {
        IntUserPowerCalloutWorker();
        return 0;
    }

    /* Read-only routines only need a shared lock; the rest stay exclusive */
    switch (Routine)
    {
        case NOPARAM_ROUTINE_GETMSESSAGEPOS:
        case NOPARAM_ROUTINE_GETIMESHOWSTATUS:
        case NOPARAM_ROUTINE_ISCONSOLEMODE:
        case NOPARAM_ROUTINE_ROS_ISDEFAULTSYSCOLORS:
        case NOPARAM_ROUTINE_ROS_GETCURRENTHOOK:
        case NOPARAM_ROUTINE_MSQCLEARWAKEMASK:
            UserEnterShared();
            break;
        default:
            UserEnterExclusive();
            break;
    }

    switch (Routine)
    {
        case NOPARAM_ROUTINE_CREATEMENU:
            Result = (DWORD_PTR)UserCreateMenu(GetW32ThreadInfo()->rpdesk, FALSE);
            break;

        case NOPARAM_ROUTINE_CREATEMENUPOPUP:
            Result = (DWORD_PTR)UserCreateMenu(GetW32ThreadInfo()->rpdesk, TRUE);
            break;

        case NOPARAM_ROUTINE_DESTROY_CARET:
            Result = (DWORD_PTR)co_IntDestroyCaret(PsGetCurrentThread()->Tcb.Win32Thread);
            break;

        case NOPARAM_ROUTINE_INIT_MESSAGE_PUMP:
            Result = (DWORD_PTR)IntInitMessagePumpHook();
            break;

        case NOPARAM_ROUTINE_UNINIT_MESSAGE_PUMP:
            Result = (DWORD_PTR)IntUninitMessagePumpHook();
            break;

        case NOPARAM_ROUTINE_MSQCLEARWAKEMASK:
            Result = (DWORD_PTR)IntMsqClearWakeMask();
            break;

        case NOPARAM_ROUTINE_ROS_DRAINCOMPLETIONS:
        {
            PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

            co_CoreMsgDrainCompletions(pti);
            Result = CoreMsgDrainsCompletions(pti) ? (DWORD_PTR)pti->hCompletionPortClient : 0;
            break;
        }

        case NOPARAM_ROUTINE_GETMSESSAGEPOS:
        {
            PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
            POINT Last = pti->ptLast;

            if (UserDpiIsVirtualThread(pti))
                UserDpiPointToLogical(&Last);
            Result = (DWORD_PTR)MAKELONG(Last.x, Last.y);
            break;
        }

        case NOPARAM_ROUTINE_RELEASECAPTURE:
            Result = (DWORD_PTR)IntReleaseCapture();
            break;

        case NOPARAM_ROUTINE_LOADUSERAPIHOOK:
            Result = UserLoadApiHook();
            break;

        case NOPARAM_ROUTINE_ZAPACTIVEANDFOUS:
        {
            PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
            TRACE("Zapping the Active and Focus window out of the Queue!\n");
            pti->MessageQueue->spwndFocus = NULL;
            pti->MessageQueue->spwndActive = NULL;
            Result = 0;
            break;
        }

        case NOPARAM_ROUTINE_GETIMESHOWSTATUS:
            Result = !!gfIMEShowStatus;
            break;

        /* this is a ReactOS only case and is needed for gui-on-demand */
        case NOPARAM_ROUTINE_ISCONSOLEMODE:
            Result = (ScreenDeviceContext == NULL);
            break;

        case NOPARAM_ROUTINE_ROS_ISDEFAULTSYSCOLORS:
        {
            PPROCESSINFO ppi = PsGetCurrentProcessWin32Process();

            Result = ppi && (ppi->W32PF_flags & W32PF_DEFAULTSYSCOLORS);
            break;
        }

        case NOPARAM_ROUTINE_ROS_GETCURRENTHOOK:
        {
            PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

            if (pti && pti->sphkCurrent)
                Result = pti->sphkCurrent->HookId - WH_MINHOOK + 1;
            break;
        }

        case NOPARAM_ROUTINE_UPDATEPERUSERIMMENABLING:
            if (UserIsIMMEnabled())
                gpsi->dwSRVIFlags |= SRVINFO_IMM32;
            else
                gpsi->dwSRVIFlags &= ~SRVINFO_IMM32;

            Result = TRUE; // Always return TRUE.
            break;

        default:
            ERR("Calling invalid routine number 0x%x in NtUserCallNoParam\n", Routine);
            EngSetLastError(ERROR_INVALID_PARAMETER);
            break;
    }

    TRACE("Leave NtUserCallNoParam, ret=%p\n",(PVOID)Result);
    UserLeave();

    return Result;
}


static DECLSPEC_NOINLINE BOOL
IntGetDirectSendProc(HWND hWnd, PROS_DIRECTSENDPROC UserInfo)
{
    const ULONG Hooks = HOOKID_TO_FLAG(WH_CALLWNDPROC) | HOOKID_TO_FLAG(WH_CALLWNDPROCRET);
    ROS_DIRECTSENDPROC Info = { 0 };
    PTHREADINFO pti;
    PWND Window;
    BOOL Ret = FALSE;

    UserEnterShared();
    pti = PsGetCurrentThreadWin32Thread();
    Window = UserGetWindowObject(hWnd);
    if (Window && Window->head.pti == pti &&
        !(Window->state & WNDS_SERVERSIDEWINDOWPROC) &&
        !(pti->fsHooks & Hooks) &&
        !(pti->pDeskInfo && (pti->pDeskInfo->fsHooks & Hooks)))
    {
        Info.Proc = (ULONG64)(ULONG_PTR)Window->lpfnWndProc;
        Info.IsAnsi = !Window->Unicode;
        Ret = TRUE;
    }
    UserLeave();

    if (!Ret)
        return FALSE;

    _SEH2_TRY
    {
        ProbeForWrite(UserInfo, sizeof(*UserInfo), 1);
        RtlCopyMemory(UserInfo, &Info, sizeof(Info));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Ret = FALSE;
    }
    _SEH2_END;

    return Ret;
}

/*
 * @implemented
 */
DWORD_PTR
APIENTRY
NtUserCallOneParam(
    DWORD_PTR Param,
    DWORD Routine)
{
    DWORD_PTR Result;

    TRACE("Enter NtUserCallOneParam\n");

    /* Read-only routines only need a shared lock; the rest stay exclusive */
    switch (Routine)
    {
        case ONEPARAM_ROUTINE_GETDESKTOPMAPPING:
        case ONEPARAM_ROUTINE_ROS_GETGRAYBRUSH:
        case ONEPARAM_ROUTINE_ROS_GETSYSCOLOR:
        case ONEPARAM_ROUTINE_ROS_GETDEFAULTSYSCOLOR:
        case ONEPARAM_ROUTINE_ROS_GETSYSCOLORBRUSH:
        case ONEPARAM_ROUTINE_ROS_GETSYSTEMMETRICS:
        case ONEPARAM_ROUTINE_ROS_GETDESKTOPWINDOW:
        case ONEPARAM_ROUTINE_ROS_GETSHELLWINDOW:
        case ONEPARAM_ROUTINE_ROS_GETSERVERINFO:
        case ONEPARAM_ROUTINE_WINDOWFROMDC:
        case ONEPARAM_ROUTINE_GETKEYBOARDTYPE:
        case ONEPARAM_ROUTINE_GETKEYBOARDLAYOUT:
        case ONEPARAM_ROUTINE_ENUMCLIPBOARDFORMATS:
        case ONEPARAM_ROUTINE_ISJOBUILIMITED:
        case ONEPARAM_ROUTINE_GETCURSORPOS:
        case ONEPARAM_ROUTINE_GETPROCDEFLAYOUT:
        case ONEPARAM_ROUTINE_DWMISENABLED:
        case ONEPARAM_ROUTINE_GETINPUTEVENT:
        case ONEPARAM_ROUTINE_GETQUEUESTATUS:
            UserEnterShared();
            break;
        default:
            UserEnterExclusive();
            break;
    }

    switch (Routine)
    {
        case ONEPARAM_ROUTINE_ROS_UNREGISTERPOWERSETTING:
            Result = UserUnregisterPowerSettingNotification((ULONG)Param);
            break;

        case ONEPARAM_ROUTINE_ROS_SETTHEMEACTIVE:
        {
            BOOL Active = (Param != 0);
            BOOL Current = gpsi && ((gpsi->dwSRVIFlags & SRVINFO_THEMEACTIVE) != 0);

            if (gspv.bThemeActive != Active || Current != Active)
            {
                gspv.bThemeActive = Active;
                InitMetrics();
            }
            Result = Active;
            break;
        }

        case ONEPARAM_ROUTINE_POSTQUITMESSAGE:
        {
            PTHREADINFO pti;
            pti = PsGetCurrentThreadWin32Thread();
            MsqPostQuitMessage(pti, Param);
            Result = TRUE;
            break;
        }

        case ONEPARAM_ROUTINE_BEGINDEFERWNDPOS:
        {
            PSMWP psmwp;
            HDWP hDwp = NULL;
            INT count = (INT)Param;

            if (count < 0)
            {
                EngSetLastError(ERROR_INVALID_PARAMETER);
                Result = 0;
                break;
            }

            /* Windows allows zero count, in which case it allocates context for 8 moves */
            if (count == 0) count = 8;

            if ((ULONG_PTR)count > MAXULONG_PTR / sizeof(CVR))
            {
                Result = 0;
                break;
            }

            psmwp = (PSMWP)UserCreateObject(gHandleTable,
                                            NULL,
                                            NULL,
                                            (PHANDLE)&hDwp,
                                            TYPE_SETWINDOWPOS,
                                            sizeof(SMWP));
            if (!psmwp)
            {
                Result = 0;
                break;
            }

            psmwp->acvr = ExAllocatePoolWithTag(PagedPool, count * sizeof(CVR), USERTAG_SWP);
            if (!psmwp->acvr)
            {
                UserDeleteObject(hDwp, TYPE_SETWINDOWPOS);
                Result = 0;
                break;
            }

            RtlZeroMemory(psmwp->acvr, count * sizeof(CVR));
            psmwp->bHandle = TRUE;
            psmwp->ccvr = 0;          // actualCount
            psmwp->ccvrAlloc = count; // suggestedCount
            Result = (DWORD_PTR)hDwp;
            break;
        }

        case ONEPARAM_ROUTINE_SHOWCURSOR:
            Result = (DWORD_PTR)UserShowCursor((BOOL)Param);
            break;

        case ONEPARAM_ROUTINE_GETDESKTOPMAPPING:
        {
            PTHREADINFO ti;
            ti = GetW32ThreadInfo();
            if (ti != NULL)
            {
                /* Try convert the pointer to a user mode pointer if the desktop is
                   mapped into the process */
                Result = (DWORD_PTR)DesktopHeapAddressToUser((PVOID)Param);
            }
            else
            {
                Result = 0;
            }
            break;
        }

        case ONEPARAM_ROUTINE_WINDOWFROMDC:
            Result = (DWORD_PTR)IntWindowFromDC((HDC)LongToHandle((LONG)Param));
            break;

        case ONEPARAM_ROUTINE_ROS_GETSYSTEMMETRICS:
            Result = UserGetCallerSystemMetrics((ULONG)Param);
            break;

        case ONEPARAM_ROUTINE_ROS_GETSYSCOLOR:
            Result = IntGetSysColor((INT)Param);
            break;

        case ONEPARAM_ROUTINE_ROS_GETDEFAULTSYSCOLOR:
            Result = IntGetDefaultSysColor((INT)Param);
            break;

        case ONEPARAM_ROUTINE_ROS_GETSYSCOLORBRUSH:
            Result = (DWORD_PTR)IntGetSysColorBrush((INT)Param);
            break;

        case ONEPARAM_ROUTINE_ROS_GETGRAYBRUSH:
            Result = (DWORD_PTR)gpsi->hbrGray;
            break;

        case ONEPARAM_ROUTINE_ROS_GETSERVERINFO:
            switch (Param)
            {
                case ROS_SERVERINFO_INSTALLEDEVENTHOOKS:
                    Result = gpsi->dwInstalledEventHooks;
                    break;
                case ROS_SERVERINFO_LASTRITEVENTTICKCOUNT:
                    Result = gpsi->dwLastRITEventTickCount;
                    break;
                case ROS_SERVERINFO_PUSIFLAGS:
                    Result = gpsi->PUSIFlags;
                    break;
                case ROS_SERVERINFO_BITCOUNT:
                    Result = gpsi->BitCount;
                    break;
                case ROS_SERVERINFO_HICONSMWINDOWS:
                    Result = (DWORD_PTR)gpsi->hIconSmWindows;
                    break;
                case ROS_SERVERINFO_HICONWINDOWS:
                    Result = (DWORD_PTR)gpsi->hIconWindows;
                    break;
                case ROS_SERVERINFO_ATOMICONPROP:
                    Result = gpsi->atomIconProp;
                    break;
                case ROS_SERVERINFO_ATOMICONSMPROP:
                    Result = gpsi->atomIconSmProp;
                    break;
                case ROS_SERVERINFO_SRVIFLAGS:
                    Result = gpsi->dwSRVIFlags;
                    break;
                case ROS_SERVERINFO_LOGPIXELS:
                    Result = gpsi->dmLogPixels;
                    break;
                case ROS_SERVERINFO_PADDEDBORDER:
                    Result = gpsi->aiSysMet[SM_CXPADDEDBORDER];
                    break;
                default:
                    EngSetLastError(ERROR_INVALID_PARAMETER);
                    Result = 0;
                    break;
            }
            break;

        case ONEPARAM_ROUTINE_ROS_GETDESKTOPWINDOW:
        {
            PWND pwndDesktop = UserGetDesktopWindow();
            Result = (DWORD_PTR)(pwndDesktop ? UserHMGetHandle(pwndDesktop) : NULL);
            break;
        }

        case ONEPARAM_ROUTINE_ROS_GETSHELLWINDOW:
        {
            PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
            Result = (DWORD_PTR)((pti && pti->pDeskInfo) ? pti->pDeskInfo->hShellWindow : NULL);
            break;
        }

        case ONEPARAM_ROUTINE_ROS_USEDEFAULTSYSCOLORS:
        {
            PPROCESSINFO ppi = PsGetCurrentProcessWin32Process();

            Result = !!(ppi->W32PF_flags & W32PF_DEFAULTSYSCOLORS);
            if (Param)
                ppi->W32PF_flags |= W32PF_DEFAULTSYSCOLORS;
            else
                ppi->W32PF_flags &= ~W32PF_DEFAULTSYSCOLORS;
            break;
        }

        case ONEPARAM_ROUTINE_SWAPMOUSEBUTTON:
        {
            Result = gspv.bMouseBtnSwap;
            gspv.bMouseBtnSwap = Param ? TRUE : FALSE;
            gpsi->aiSysMet[SM_SWAPBUTTON] = gspv.bMouseBtnSwap;
            break;
        }

        case ONEPARAM_ROUTINE_SETCARETBLINKTIME:
            Result = (DWORD_PTR)IntSetCaretBlinkTime((UINT)Param);
            break;

        case ONEPARAM_ROUTINE_SETMESSAGEEXTRAINFO:
            Result = (DWORD_PTR)MsqSetMessageExtraInfo((LPARAM)Param);
            break;

        case ONEPARAM_ROUTINE_CREATEEMPTYCUROBJECT:
        {
            if (!(Result = (DWORD_PTR)IntCreateCurIconHandle((DWORD)Param)))
            {
                EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
                Result = 0;
            }
            break;
        }

        case ONEPARAM_ROUTINE_ENABLEPROCWNDGHSTING:
        {
            BOOL Enable;
            PPROCESSINFO Process = PsGetCurrentProcessWin32Process();

            if (Process != NULL)
            {
                Enable = (BOOL)(Param != 0);

                if (Enable)
                {
                    Process->W32PF_flags &= ~W32PF_NOWINDOWGHOSTING;
                }
                else
                {
                    Process->W32PF_flags |= W32PF_NOWINDOWGHOSTING;
                }

                Result = TRUE;
                break;
            }

            Result = FALSE;
            break;
        }

        case ONEPARAM_ROUTINE_DWMATTACH:
        {
            /* dwm.exe attaches/detaches as the desktop compositor (Param
             * points at a DWM_ATTACH). While attached, the kernel compose
             * pass yields and dwm owns compose+present. Returns an NTSTATUS;
             * the damage wake + vblank events come back in the struct. */
            Result = (DWORD_PTR)IntCompositionDwmAttach((PVOID)Param);
            break;
        }

        case ONEPARAM_ROUTINE_DWMCHROME:
            Result = (DWORD_PTR)IntCompositionDwmChrome((PVOID)Param);
            break;

        case ONEPARAM_ROUTINE_DWMGETFRAME:
        {
            /* dwm.exe pulls one frame (Z-ordered window backings) into its
             * buffer at Param; see IntCompositionDwmGetFrame. Returns an
             * NTSTATUS in Result. */
            Result = (DWORD_PTR)IntCompositionDwmGetFrame((PVOID)Param);
            break;
        }

        case ONEPARAM_ROUTINE_DWMISENABLED:
            UNREFERENCED_PARAMETER(Param);
            Result = IntCompositionIsEnabled();
            break;

        case ONEPARAM_ROUTINE_DWMOPENSURFACE:
        {
            /* Open a window FRONT section into dwm's process; Param points at
             * a DWM_OPEN_SURFACE. Returns an NTSTATUS in Result. */
            Result = (DWORD_PTR)IntCompositionDwmOpenSurface((PVOID)Param);
            break;
        }

        case ONEPARAM_ROUTINE_DWMDXSURFACE:
        {
            Result = (DWORD_PTR)IntCompositionDwmDxSurface((PVOID)Param);
            break;
        }

        case ONEPARAM_ROUTINE_DWMSETBLUR:
        {
            Result = (DWORD_PTR)IntCompositionDwmSetBlur((PVOID)Param);
            break;
        }

        case ONEPARAM_ROUTINE_DWMSETGPUOUTPUT:
        {
            Result = (DWORD_PTR)IntCompositionDwmSetGpuOutput((PVOID)Param);
            break;
        }

        case ONEPARAM_ROUTINE_DWMFLUSH:
            Result = (DWORD_PTR)IntCompositionDwmFlush();
            break;

        case ONEPARAM_ROUTINE_DWMPRESENTED:
            Result = (DWORD_PTR)IntCompositionDwmPresented(Param);
            break;

        case ONEPARAM_ROUTINE_DWMDCOMP:
            Result = (DWORD_PTR)IntDCompositionCall((PVOID)Param);
            break;

        case ONEPARAM_ROUTINE_GETINPUTEVENT:
            Result = (DWORD_PTR)IntMsqSetWakeMask(Param);
            break;

        case ONEPARAM_ROUTINE_GETKEYBOARDTYPE:
            Result = UserGetKeyboardType(Param);
            break;

        case ONEPARAM_ROUTINE_GETKEYBOARDLAYOUT:
            Result = (DWORD_PTR)UserGetKeyboardLayout(Param);
            break;

        case ONEPARAM_ROUTINE_RELEASEDC:
            Result = UserReleaseDC(NULL, (HDC)LongToHandle((LONG)Param), FALSE);
            break;

        case ONEPARAM_ROUTINE_REALIZEPALETTE:
            Result = UserRealizePalette((HDC)LongToHandle((LONG)Param));
            break;

        case ONEPARAM_ROUTINE_GETQUEUESTATUS:
        {
            Result = IntGetQueueStatus((DWORD)Param);
            break;
        }

        case ONEPARAM_ROUTINE_ENUMCLIPBOARDFORMATS:
            Result = UserEnumClipboardFormats(Param);
            break;

        case ONEPARAM_ROUTINE_ISJOBUILIMITED:
            Result = IntIsJobUiLimited((ULONG)Param);
            break;

        case ONEPARAM_ROUTINE_GETCURSORPOS:
        {
            PPOINTL pptl;
            PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
            Result = TRUE;
            if (pti->rpdesk != IntGetActiveDesktop())
            {
                Result = FALSE;
                break;
            }
            _SEH2_TRY
            {
                POINT Cursor = gpsi->ptCursor;

                if (UserDpiIsVirtualThread(pti))
                    UserDpiPointToLogical(&Cursor);
                ProbeForWrite((POINT*)Param,sizeof(POINT),1);
               pptl = (PPOINTL)Param;
               *pptl = *(PPOINTL)&Cursor;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                SetLastNtError(_SEH2_GetExceptionCode());
                Result = FALSE;
            }
            _SEH2_END;
            break;
        }

        case ONEPARAM_ROUTINE_SETPROCDEFLAYOUT:
        {
            PPROCESSINFO ppi;
            if (Param & LAYOUT_ORIENTATIONMASK || Param == LAYOUT_LTR)
            {
                ppi = PsGetCurrentProcessWin32Process();
                ppi->dwLayout = Param;
                Result = TRUE;
                break;
            }
            EngSetLastError(ERROR_INVALID_PARAMETER);
            Result = FALSE;
            break;
        }

        case ONEPARAM_ROUTINE_GETPROCDEFLAYOUT:
        {
            PPROCESSINFO ppi;
            PDWORD pdwLayout;
            Result = TRUE;

            if (UserIsCsrProcess(PsGetCurrentProcess()))
            {
                EngSetLastError(ERROR_INVALID_ACCESS);
                Result = FALSE;
                break;
            }

            if (!Param)
            {
                EngSetLastError(ERROR_NOACCESS);
                Result = FALSE;
                break;
            }

            ppi = PsGetCurrentProcessWin32Process();
            _SEH2_TRY
            {
               pdwLayout = (PDWORD)Param;
               *pdwLayout = ppi->dwLayout;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                SetLastNtError(_SEH2_GetExceptionCode());
                Result = FALSE;
            }
            _SEH2_END;
            break;
        }

        case ONEPARAM_ROUTINE_REPLYMESSAGE:
            Result = co_MsqReplyMessage((LRESULT)Param);
            break;

        case ONEPARAM_ROUTINE_MESSAGEBEEP:
            /* TODO: Implement sound sentry */
            Result = UserPostMessage(hwndSAS, WM_LOGONNOTIFY, LN_MESSAGE_BEEP, Param);
           break;

        case ONEPARAM_ROUTINE_CREATESYSTEMTHREADS:
            Result = UserSystemThreadProc(Param);
            break;

        case ONEPARAM_ROUTINE_LOCKFOREGNDWINDOW:
            Result = (DWORD_PTR)IntLockSetForegroundWindow(Param);
            break;

        case ONEPARAM_ROUTINE_ALLOWSETFOREGND:
            Result = (DWORD_PTR)IntAllowSetForegroundWindow(Param);
            break;

        default:
            ERR("Calling invalid routine number 0x%x in NtUserCallOneParam(), Param=0x%x\n",
                Routine, Param);
            EngSetLastError(ERROR_INVALID_PARAMETER);
            Result = 0;
            break;
    }

   TRACE("Leave NtUserCallOneParam, ret=%p\n", (PVOID)Result);
   UserLeave();

   return Result;
}


/*
 * @implemented
 */
DWORD_PTR
APIENTRY
NtUserCallTwoParam(
    DWORD_PTR Param1,
    DWORD_PTR Param2,
    DWORD Routine)
{
    PWND Window;
    DWORD_PTR Ret;
    TRACE("Enter NtUserCallTwoParam\n");
    UserEnterExclusive();

    switch (Routine)
    {
        case ROS_WTS_REGISTER:
        case ROS_WTS_UNREGISTER:
            Window = UserGetWindowObject((HWND)Param1);
            Ret = FALSE;
            if (!Window)
                break;
            if (Window->head.pti->ppi != gptiCurrent->ppi)
            {
                EngSetLastError(ERROR_ACCESS_DENIED);
                break;
            }
            if (Routine == ROS_WTS_REGISTER)
                Ret = IntRegisterSessionNotification(Window, (ULONG)Param2);
            else
                Ret = IntUnregisterSessionNotification(Window, FALSE);
            break;

        case ROS_WTS_NOTIFY:
            Ret = IntNotifySessionChange((ULONG)Param1, (ULONG)Param2);
            break;

        case ROS_CONSOLE_ATTACH:
        case ROS_CONSOLE_DETACH:
            if (!UserIsLogonProcess(PsGetCurrentProcessId()) || Param1 != PsGetCurrentProcessSessionId())
            {
                Ret = ERROR_ACCESS_DENIED;
                break;
            }
            Ret = Routine == ROS_CONSOLE_ATTACH ? UserAttachConsole() : UserDetachConsole();
            break;

        case ROS_TOUCH_REGISTER:
        case ROS_TOUCH_UNREGISTER:
        case ROS_TOUCH_QUERY:
        {
            Window = UserGetWindowObject((HWND)Param1);
            Ret = FALSE;
            if (!Window)
                break;

            if (Window->head.pti->rpdesk != gptiCurrent->rpdesk ||
                (Routine != ROS_TOUCH_QUERY && Window->head.pti != gptiCurrent))
            {
                EngSetLastError(ERROR_ACCESS_DENIED);
                break;
            }

            if (Routine == ROS_TOUCH_QUERY)
                Ret = (DWORD_PTR)UserGetProp(Window, AtomTouchWindow, TRUE);
            else if (Routine == ROS_TOUCH_UNREGISTER)
            {
                UserRemoveProp(Window, AtomTouchWindow, TRUE);
                Ret = TRUE;
            }
            else if (Param2 & ~ROS_TOUCH_VALID_FLAGS)
                EngSetLastError(ERROR_INVALID_FLAGS);
            else
            {
                Ret = UserSetProp(Window, AtomTouchWindow, (HANDLE)(Param2 | ROS_TOUCH_REGISTERED), TRUE);
                if (!Ret)
                    EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            }
            break;
        }
        case TWOPARAM_ROUTINE_ROS_GETCALLPROCINFO:
        {
            WNDPROC_INFO ProcInfo;
            ROS_CALLPROCINFO Info = {0};

            Ret = UserGetCallProcInfo((HANDLE)Param1, &ProcInfo);
            if (!Ret)
                break;

            Info.WindowProc = (ULONG_PTR)ProcInfo.WindowProc;
            Info.IsUnicode = ProcInfo.IsUnicode;
            _SEH2_TRY
            {
                ProbeForWrite((PVOID)Param2, sizeof(Info), sizeof(ULONG));
                RtlCopyMemory((PVOID)Param2, &Info, sizeof(Info));
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                SetLastNtError(_SEH2_GetExceptionCode());
                Ret = FALSE;
            }
            _SEH2_END;
            break;
        }

        case TWOPARAM_ROUTINE_ROS_GETMONITORDPI:
        {
            PMONITOR Monitor = UserGetMonitorObject((HMONITOR)Param1);

            Ret = Monitor != NULL ? Monitor->Dpi : 0;
            break;
        }

        case ROS_SET_MONITOR_DPI:
        {
            PMONITOR Monitor = UserGetMonitorObject((HMONITOR)Param1);

            Ret = Monitor != NULL && UserSetMonitorDpi(Monitor, (UINT)Param2);
            if (Ret)
                co_UserDpiMonitorChanged();
            break;
        }

        case TWOPARAM_ROUTINE_ROS_QUERYMENU:
        {
            PMENU Menu = UserGetMenuObject((HMENU)Param1);
            ROS_MENUQUERY Query;

            Ret = FALSE;
            if (!Menu)
                break;
            if (UserObjectMarkedDestroy((HANDLE)Param1))
            {
                EngSetLastError(ERROR_INVALID_MENU_HANDLE);
                break;
            }

            Query.hbrBack = (ULONG_PTR)Menu->hbrBack;
            Query.dwMenuData = Menu->dwMenuData;
            Query.cItems = Menu->cItems;
            Query.fFlags = Menu->fFlags;
            Query.dwContextHelpId = Menu->dwContextHelpId;
            Query.cyMax = Menu->cyMax;
            Ret = TRUE;
            _SEH2_TRY
            {
                ProbeForWrite((PVOID)Param2, sizeof(Query), sizeof(ULONG));
                RtlCopyMemory((PVOID)Param2, &Query, sizeof(Query));
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                SetLastNtError(_SEH2_GetExceptionCode());
                Ret = FALSE;
            }
            _SEH2_END;
            break;
        }

        case TWOPARAM_ROUTINE_REDRAWTITLE:
        {
            Window = UserGetWindowObject((HWND)Param1);
            Ret = (DWORD_PTR)UserPaintCaption(Window, (INT)Param2);
            break;
        }

        case TWOPARAM_ROUTINE_SETMENUBARHEIGHT:
        {
            PMENU MenuObject = IntGetMenuObject((HMENU)Param1);
            if (!MenuObject)
            {
                Ret = 0;
                break;
            }

            if (Param2 > 0)
            {
                Ret = (MenuObject->cyMenu == (int)Param2);
                MenuObject->cyMenu = (int)Param2;
            }
            else
                Ret = (DWORD_PTR)MenuObject->cyMenu;
            IntReleaseMenuObject(MenuObject);
            break;
        }

        case TWOPARAM_ROUTINE_ROS_REGISTERPOWERSETTING:
            Ret = UserRegisterPowerSettingNotification((HANDLE)Param1, (LPCGUID)Param2, FALSE);
            break;

        case TWOPARAM_ROUTINE_ROS_REGISTERSERVICEPOWERSETTING:
            Ret = UserRegisterPowerSettingNotification((HANDLE)Param1, (LPCGUID)Param2, TRUE);
            break;

        case TWOPARAM_ROUTINE_SETGUITHRDHANDLE:
        {
            PTHREADINFO pti = (PTHREADINFO)PsGetCurrentThreadWin32Thread();
            ASSERT(pti->MessageQueue);
            Ret = (DWORD_PTR)MsqSetStateWindow(pti, (ULONG)Param1, (HWND)Param2);
            break;
        }

        case TWOPARAM_ROUTINE_ENABLEWINDOW:
            Ret = IntEnableWindow((HWND)Param1, (BOOL)Param2);
            break;

        case TWOPARAM_ROUTINE_SHOWOWNEDPOPUPS:
        {
            Window = UserGetWindowObject((HWND)Param1);
            if (!Window)
            {
                Ret = 0;
                break;
            }

            Ret = (DWORD_PTR)IntShowOwnedPopups(Window, (BOOL)Param2);
            break;
        }

        case TWOPARAM_ROUTINE_ROS_UPDATEUISTATE:
        {
            WPARAM wParam;
            Window = UserGetWindowObject((HWND)Param1);
            if (!Window)
            {
                Ret = 0;
                break;
            }

            /* Unpack wParam */
            wParam = MAKEWPARAM((Param2 >> 3) & 0x3,
                                Param2 & (UISF_HIDEFOCUS | UISF_HIDEACCEL | UISF_ACTIVE));

            Ret = UserUpdateUiState(Window, wParam);
            break;
        }

        case TWOPARAM_ROUTINE_SWITCHTOTHISWINDOW:
        {
            HWND hwnd = (HWND)Param1;
            BOOL fAltTab = (BOOL)Param2;
            Ret = 0;
            Window = UserGetWindowObject(hwnd);
            if (!Window)
                break;

            if (gpqForeground && !fAltTab)
            {
                PWND pwndActive = gpqForeground->spwndActive;
                if (pwndActive && !(pwndActive->ExStyle & WS_EX_TOPMOST))
                {
                    co_WinPosSetWindowPos(pwndActive, HWND_BOTTOM, 0, 0, 0, 0,
                                          SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE |
                                          SWP_ASYNCWINDOWPOS);
                }

                UserSetActiveWindow(Window);
                break;
            }

            co_IntSetForegroundWindow(Window);

            if (fAltTab && (Window->style & WS_MINIMIZE))
            {
                MSG msg = { UserHMGetHandle(Window), WM_SYSCOMMAND, SC_RESTORE, 0 };
                MsqPostMessage(Window->head.pti, &msg, FALSE, QS_POSTMESSAGE, 0, 0);
            }
            break;
        }

        case TWOPARAM_ROUTINE_SETCARETPOS:
            Ret = (DWORD_PTR)co_IntSetCaretPos((int)Param1, (int)Param2);
            break;

        case TWOPARAM_ROUTINE_REGISTERLOGONPROCESS:
            Ret = (DWORD_PTR)co_IntRegisterLogonProcess((HANDLE)Param1, (BOOL)Param2);
            break;

        case TWOPARAM_ROUTINE_SETCURSORPOS:
        case TWOPARAM_ROUTINE_SETPHYSCURSORPOS:
        {
            PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

            if (pti->rpdesk != IntGetActiveDesktop())
            {
                Ret = FALSE;
                break;
            }
            if (Routine == TWOPARAM_ROUTINE_SETCURSORPOS && UserDpiIsVirtualCaller())
            {
                Param1 = (DWORD_PTR)(INT)UserDpiToPhysical((INT)Param1);
                Param2 = (DWORD_PTR)(INT)UserDpiToPhysical((INT)Param2);
            }
            Ret = (DWORD_PTR)UserSetCursorPos((int)Param1, (int)Param2, 0, 0, FALSE);
            break;
        }

        case TWOPARAM_ROUTINE_UNHOOKWINDOWSHOOK:
            Ret = IntUnhookWindowsHook((int)Param1, (HOOKPROC)Param2);
            break;

        case TWOPARAM_ROUTINE_DWMCLOAK:
            Ret = (DWORD_PTR)IntSetWindowCloak(UserGetWindowObject((HWND)Param1), Param2 != 0);
            break;

        default:
            ERR("Calling invalid routine number 0x%x in NtUserCallTwoParam(), Param1=0x%x Parm2=0x%x\n",
                Routine, Param1, Param2);
            EngSetLastError(ERROR_INVALID_PARAMETER);
            Ret = 0;
    }


    TRACE("Leave NtUserCallTwoParam, ret=%p\n", (PVOID)Ret);
    UserLeave();

    return Ret;
}


/*
 * @unimplemented
 */
BOOL
APIENTRY
NtUserCallHwndLock(
    HWND hWnd,
    DWORD Routine)
{
    BOOL Ret = FALSE;
    PWND Window;
    USER_REFERENCE_ENTRY Ref;

    TRACE("Enter NtUserCallHwndLock\n");
    UserEnterExclusive();

    if (!(Window = UserGetWindowObject(hWnd)))
    {
        Ret = FALSE;
        goto Exit;
    }

    UserRefObjectCo(Window, &Ref);

    /* FIXME: Routine can be 0x53 - 0x5E */
    switch (Routine)
    {
        case HWNDLOCK_ROUTINE_ARRANGEICONICWINDOWS:
            Ret = (BOOL)co_WinPosArrangeIconicWindows(Window);
            break;

        case HWNDLOCK_ROUTINE_DRAWMENUBAR:
        {
            TRACE("HWNDLOCK_ROUTINE_DRAWMENUBAR\n");
            Ret = TRUE;
            if ((Window->style & (WS_CHILD | WS_POPUP)) != WS_CHILD)
            {
                PMENU Menu = Window->IDMenu ? UserGetMenuObject(UlongToHandle(Window->IDMenu)) : NULL;

                if (Menu)
                    Menu->cyMenu = 0;

                co_WinPosSetWindowPos(Window,
                                      HWND_DESKTOP,
                                      0, 0, 0, 0,
                                      SWP_NOSIZE |
                                      SWP_NOMOVE |
                                      SWP_NOZORDER |
                                      SWP_NOACTIVATE |
                                      SWP_FRAMECHANGED);
            }
            break;
        }

        case HWNDLOCK_ROUTINE_REDRAWFRAME:
            co_WinPosSetWindowPos(Window,
                                  HWND_DESKTOP,
                                  0, 0, 0, 0,
                                  SWP_NOSIZE |
                                  SWP_NOMOVE |
                                  SWP_NOZORDER |
                                  SWP_NOACTIVATE |
                                  SWP_FRAMECHANGED);
            Ret = TRUE;
            break;

        case HWNDLOCK_ROUTINE_REDRAWFRAMEANDHOOK:
            co_WinPosSetWindowPos(Window,
                                  HWND_DESKTOP,
                                  0, 0, 0, 0,
                                  SWP_NOSIZE |
                                  SWP_NOMOVE |
                                  SWP_NOZORDER |
                                  SWP_NOACTIVATE |
                                  SWP_FRAMECHANGED);
            if (!Window->spwndOwner && !IntGetParent(Window))
            {
                co_IntShellHookNotify(HSHELL_REDRAW, (WPARAM)hWnd, FALSE); // FIXME Flashing?
            }
            Ret = TRUE;
            break;

        case HWNDLOCK_ROUTINE_SETFOREGROUNDWINDOW:
        {
            PUSER_MESSAGE_QUEUE ForegroundBefore = IntGetFocusMessageQueue();

            TRACE("co_IntSetForegroundWindow 1 0x%p\n", hWnd);
            if (Window->head.rpdesk != gpdeskInputDesktop)
            {
                Ret = FALSE;
                break;
            }
            Ret = co_IntSetForegroundWindow(Window);
            if (Ret && IntGetFocusMessageQueue() != ForegroundBefore && IntGetFocusMessageQueue() != NULL)
                IntGetSysCursorInfo()->bClipped = FALSE;
            TRACE("co_IntSetForegroundWindow 2 0x%p\n", hWnd);
            break;
        }

        case HWNDLOCK_ROUTINE_SETFOREGROUNDWINDOWMOUSE:
            TRACE("co_IntSetForegroundWindow M 1 0x%p\n", hWnd);
            Ret = co_IntSetForegroundWindowMouse(Window);
            TRACE("co_IntSetForegroundWindow M 2 0x%p\n", hWnd);
            break;

        case HWNDLOCK_ROUTINE_UPDATEWINDOW:
            co_IntUpdateWindows(Window, RDW_ALLCHILDREN, FALSE);
            Ret = TRUE;
            break;

        case HWNDLOCK_ROUTINE_CHECKIMESHOWSTATUSINTHRD:
            IntCheckImeShowStatusInThread(Window);
            break;
    }

    UserDerefObjectCo(Window);

Exit:
    TRACE("Leave NtUserCallHwndLock, ret=%u\n", Ret);
    UserLeave();

    return Ret;
}

static
HWND
IntSetTaskmanWindow(
    HWND hWnd)
{
    PDESKTOPINFO DeskInfo;
    HWND Ret = NULL;

    UserEnterExclusive();
    DeskInfo = GetW32ThreadInfo()->pDeskInfo;
    ASSERT(DeskInfo != NULL);
    if (hWnd == NULL || UserGetWindowObject(hWnd) != NULL)
    {
        if (hWnd != NULL && DeskInfo->hTaskManWindow != NULL)
        {
            EngSetLastError(ERROR_ACCESS_DENIED);
        }
        else
        {
            DeskInfo->hTaskManWindow = hWnd;
            Ret = (HWND)(ULONG_PTR)TRUE;
        }
    }
    UserLeave();
    return Ret;
}

/*
 * @unimplemented
 */
HWND
APIENTRY
NtUserCallHwndOpt(
    HWND hWnd,
    DWORD Routine)
{
    switch (Routine)
    {
        case HWNDOPT_ROUTINE_SETPROGMANWINDOW:
            GetW32ThreadInfo()->pDeskInfo->hProgmanWindow = hWnd;
            break;

        case HWNDOPT_ROUTINE_SETTASKMANWINDOW:
            return IntSetTaskmanWindow(hWnd);
    }

    return hWnd;
}

DWORD_PTR
APIENTRY
NtUserCallHwnd(
    HWND hWnd,
    DWORD Routine)
{
    switch (Routine)
    {
        case HWND_ROUTINE_GETWNDCONTEXTHLPID:
        {
            PWND Window;
            DWORD HelpId;

            UserEnterShared();

            if (!(Window = UserGetWindowObject(hWnd)))
            {
                UserLeave();
                return 0;
            }

            HelpId = HandleToUlong(UserGetProp(Window, gpsi->atomContextHelpIdProp, TRUE));

            UserLeave();
            return HelpId;
        }

        case HWND_ROUTINE_REGISTERSHELLHOOKWINDOW:
            if (IntIsWindow(hWnd))
                return IntRegisterShellHookWindow(hWnd);
            return FALSE;
            break;

        case HWND_ROUTINE_DEREGISTERSHELLHOOKWINDOW:
            if (IntIsWindow(hWnd))
                return IntDeRegisterShellHookWindow(hWnd);
            return FALSE;

        case HWND_ROUTINE_SETMSGBOX:
        {
            PWND Window;
            UserEnterExclusive();
            if ((Window = UserGetWindowObject(hWnd)))
            {
                Window->state |= WNDS_MSGBOX;
            }
            UserLeave();
            return FALSE;
        }

        case HWND_ROUTINE_DWP_GETENABLEDPOPUP:
        {
            PWND pWnd;
            UserEnterShared();
            pWnd = UserGetWindowObject(hWnd);
            if (pWnd)
                pWnd = DWP_GetEnabledPopup(pWnd);
            UserLeave();
            return (DWORD_PTR)pWnd;
        }

        case HWND_ROUTINE_ROS_GETDIALOGPOINTER:
        {
            PWND Window;
            DWORD_PTR DialogPointer = 0;

            UserEnterShared();
            Window = UserGetWindowObject(hWnd);
            if (Window && Window->head.pti->ppi == PsGetCurrentProcessWin32Process()) DialogPointer = (DWORD_PTR)Window->DialogPointer;
            UserLeave();
            return DialogPointer;
        }

        case HWND_ROUTINE_ROS_ISWINDOW:
            return IntIsWindow(hWnd);

        case HWND_ROUTINE_ROS_ISWINDOWVISIBLE:
        {
            PWND Window;
            BOOL Visible = FALSE;

            UserEnterShared();
            Window = UserGetWindowObject(hWnd);
            if (Window)
                Visible = IntIsWindowVisible(Window);
            UserLeave();
            return Visible;
        }

        case HWND_ROUTINE_ROS_GETLASTACTIVEPOPUP:
        {
            PWND Window;
            HWND Ret = hWnd;

            UserEnterShared();
            Window = UserGetWindowObject(hWnd);
            if (Window && Window->spwndLastActive)
                Ret = UserHMGetHandle(Window->spwndLastActive);
            UserLeave();
            return (DWORD_PTR)Ret;
        }

        case HWND_ROUTINE_ROS_ISWINDOWUNICODE:
        {
            PWND Window;
            BOOL Unicode = FALSE;

            UserEnterShared();
            Window = UserGetWindowObject(hWnd);
            if (Window)
                Unicode = Window->Unicode;
            UserLeave();
            return Unicode;
        }

        case HWND_ROUTINE_ROS_GETWINDOWSTATE:
        {
            PWND Window;
            DWORD State = 0;

            UserEnterShared();
            Window = UserGetWindowObject(hWnd);
            if (Window) State = Window->state;
            UserLeave();
            return State;
        }

        case HWND_ROUTINE_ROS_GETWINDOWDPI:
        {
            PWND Window;
            UINT Dpi = 0;

            UserEnterShared();
            Window = UserGetWindowObject(hWnd);
            if (Window)
                Dpi = UserDpiGetWindowDpi(Window);
            UserLeave();
            return Dpi;
        }

        case ROS_REFIT_MAXIMIZED:
        {
            PWND Window;

            UserEnterExclusive();
            Window = UserGetWindowObject(hWnd);
            if (Window && (Window->style & (WS_MAXIMIZE | WS_MINIMIZE | WS_CHILD)) == WS_MAXIMIZE)
                co_IntSendMessageNoWait(hWnd, WM_ASYNC_UPDATEMAXIMIZED, 0, 0);
            UserLeave();
            return Window != NULL;
        }

        case HWND_ROUTINE_ROS_ENABLENCDPISCALING:
        {
            PWND Window;
            BOOL Ret = FALSE;

            UserEnterShared();
            Window = UserGetWindowObject(hWnd);
            if (Window && Window->head.pti == PsGetCurrentThreadWin32Thread() && !(Window->style & WS_CHILD) &&
                !(Window->state2 & WNDS2_WMCREATEMSGPROCESSED) &&
                NTUSER_DPI_CONTEXT_GET_AWARENESS(Window->DpiContext) == DPI_AWARENESS_PER_MONITOR_AWARE)
            {
                Ret = TRUE;
            }
            UserLeave();
            return Ret;
        }
    }

    STUB;

    return 0;
}

DWORD
APIENTRY
NtUserCallHwndParam(
    HWND hWnd,
    DWORD_PTR Param,
    DWORD Routine)
{

    switch (Routine)
    {
        case HWNDPARAM_ROUTINE_ROS_GETWINDOW:
        {
            HWND Ret;

            UserEnterShared();
            if (Param == GW_ENABLEDPOPUP)
            {
                PWND Window = UserGetWindowObject(hWnd);

                Window = Window ? DWP_GetEnabledPopup(Window) : NULL;
                Ret = Window ? UserHMGetHandle(Window) : NULL;
            }
            else
            {
                Ret = IntGetWindow(hWnd, (UINT)Param);
            }
            UserLeave();
            return HandleToUlong(Ret);
        }

        case HWNDPARAM_ROUTINE_ROS_CHANGEMESSAGEFILTER:
        {
            DWORD Ret;

            UserEnterExclusive();
            Ret = IntChangeWindowMessageFilter(hWnd, (UINT)(Param & 0xFFFF), (DWORD)((Param >> 16) & 0xFF));
            UserLeave();
            return Ret;
        }

        case HWNDPARAM_ROUTINE_ROS_GETDLGITEM:
        {
            PWND Window;
            PWND Child;
            HWND Ret = NULL;

            UserEnterShared();
            Window = UserGetWindowObject(hWnd);
            if (Window)
            {
                for (Child = Window->spwndChild; Child; Child = Child->spwndNext)
                {
                    if ((INT_PTR)Child->IDMenu == (INT)Param)
                    {
                        Ret = UserHMGetHandle(Child);
                        break;
                    }
                }
            }
            UserLeave();
            return HandleToUlong(Ret);
        }

        case HWNDPARAM_ROUTINE_ROS_GETCLIENTRECT:
        case HWNDPARAM_ROUTINE_ROS_GETWINDOWRECT:
        {
            PWND Window;
            RECT Rect;
            BOOL Ret = FALSE;

            UserEnterShared();
            Window = UserGetWindowObject(hWnd);
            if (Window)
            {
                if (UserIsDesktopWindow(Window))
                {
                    RECTL_vSetRect(&Rect, 0, 0, UserGetSystemMetrics(SM_CXSCREEN), UserGetSystemMetrics(SM_CYSCREEN));
                    if (UserDpiIsVirtualCaller())
                        UserDpiRectToLogical(&Rect);
                }
                else if (Routine == HWNDPARAM_ROUTINE_ROS_GETCLIENTRECT)
                {
                    Rect = Window->rcClient;
                    if (UserDpiIsVirtualCaller())
                        UserDpiRectToLogical(&Rect);
                    Rect.right -= Rect.left;
                    Rect.bottom -= Rect.top;
                    Rect.left = Rect.top = 0;
                }
                else
                {
                    Rect = Window->rcWindow;
                    if (UserDpiIsVirtualCaller())
                        UserDpiRectToLogical(&Rect);
                }
                Ret = TRUE;
            }
            UserLeave();

            if (Ret)
            {
                _SEH2_TRY
                {
                    ProbeForWrite((PRECT)Param, sizeof(Rect), 1);
                    *(PRECT)Param = Rect;
                }
                _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
                {
                    Ret = FALSE;
                }
                _SEH2_END;
            }
            return Ret;
        }

        case HWNDPARAM_ROUTINE_ROS_GETWINDOWINFO:
        {
            PWND Window;
            ROS_WINDOWINFO Info;
            BOOL Ret = FALSE;

            UserEnterShared();
            Window = UserGetWindowObject(hWnd);
            if (Window)
            {
                Info.rcWindow = Window->rcWindow;
                Info.rcClient = Window->rcClient;
                if (UserDpiIsVirtualCaller())
                {
                    UserDpiRectToLogical(&Info.rcWindow);
                    UserDpiRectToLogical(&Info.rcClient);
                }
                Info.style = Window->style;
                Info.ExStyle = Window->ExStyle;
                Info.state = Window->state;
                Info.state2 = Window->state2;
                Info.atomClassName = Window->pcls ? Window->pcls->atomClassName : 0;
                Info.fnid = Window->fnid;
                Info.hImc = HandleToUlong(Window->hImc);
                Ret = TRUE;
            }
            UserLeave();

            if (Ret)
            {
                _SEH2_TRY
                {
                    ProbeForWrite((PROS_WINDOWINFO)Param, sizeof(Info), 1);
                    *(PROS_WINDOWINFO)Param = Info;
                }
                _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
                {
                    Ret = FALSE;
                }
                _SEH2_END;
            }
            return Ret;
        }

        case HWNDPARAM_ROUTINE_ROS_GETCLASSLONGA:
        case HWNDPARAM_ROUTINE_ROS_GETCLASSLONGW:
        case HWNDPARAM_ROUTINE_ROS_GETCLASSWORD:
        {
            PWND Window;
            ULONG_PTR Ret = 0;

            UserEnterExclusive();
            Window = UserGetWindowObject(hWnd);
            if (Window && Window->pcls)
            {
                if (Routine == HWNDPARAM_ROUTINE_ROS_GETCLASSWORD)
                    Ret = UserGetClassWord(Window, (INT)Param);
                else
                    Ret = UserGetClassLongPtr(Window, (INT)Param, Routine == HWNDPARAM_ROUTINE_ROS_GETCLASSLONGA);
            }
            UserLeave();
            return Ret;
        }

        case HWNDPARAM_ROUTINE_ROS_GETDIRECTSENDPROC:
            return IntGetDirectSendProc(hWnd, (PROS_DIRECTSENDPROC)Param);

        case HWNDPARAM_ROUTINE_ROS_SETDPICHANGEBEHAVIOR:
        {
            PWND Window;
            ULONG Mask = (ULONG)((Param >> 16) & 0x7FFF);
            ULONG Values = (ULONG)(Param & Mask);
            BOOL Ret = FALSE;

            UserEnterExclusive();
            Window = UserGetWindowObject(hWnd);
            if (Window)
            {
                if (Window->head.pti->ppi != PsGetCurrentProcessWin32Process())
                {
                    EngSetLastError(ERROR_ACCESS_DENIED);
                }
                else if (Param & ROS_DPI_CHANGE_BEHAVIOR_DIALOG)
                {
                    if (!(Window->state & WNDS_DIALOGWINDOW))
                    {
                        EngSetLastError(ERROR_WINDOW_NOT_DIALOG);
                    }
                    else
                    {
                        Window->DialogDpiChangeBehavior = (Window->DialogDpiChangeBehavior & ~Mask) | Values;
                        Ret = TRUE;
                    }
                }
                else
                {
                    Window->DialogControlDpiChangeBehavior = (Window->DialogControlDpiChangeBehavior & ~Mask) | Values;
                    Ret = TRUE;
                }
            }
            UserLeave();
            return Ret;
        }

        case HWNDPARAM_ROUTINE_ROS_GETDPICHANGEBEHAVIOR:
        {
            PWND Window;
            DWORD Ret = 0;

            UserEnterShared();
            Window = UserGetWindowObject(hWnd);
            if (Window)
            {
                if (!(Param & ROS_DPI_CHANGE_BEHAVIOR_DIALOG))
                    Ret = Window->DialogControlDpiChangeBehavior;
                else if (Window->state & WNDS_DIALOGWINDOW)
                    Ret = Window->DialogDpiChangeBehavior;
                else
                    EngSetLastError(ERROR_WINDOW_NOT_DIALOG);
            }
            UserLeave();
            return Ret;
        }

        case HWNDPARAM_ROUTINE_ROS_GETWINDOWLONGA:
        case HWNDPARAM_ROUTINE_ROS_GETWINDOWLONGW:
        case HWNDPARAM_ROUTINE_ROS_GETWINDOWWORD:
        {
            PWND Window;
            PWND RelatedWindow;
            LONG_PTR Ret = 0;
            INT Index = (INT)Param;
            BOOL Ansi = Routine == HWNDPARAM_ROUTINE_ROS_GETWINDOWLONGA;
            ULONG Size = (Routine == HWNDPARAM_ROUTINE_ROS_GETWINDOWWORD) ? sizeof(WORD) : sizeof(ULONG);

            UserEnterExclusive();
            Window = UserGetWindowObject(hWnd);
            if (!Window) goto GetWindowLongExit;

            if (Index >= 0)
            {
                if ((ULONG)Index < FNID_PRIVATE_EXTRA_SIZE(Window->fnid) ||
                    (ULONG)Index > Window->cbwndExtra || Window->cbwndExtra - (ULONG)Index < Size)
                {
                    EngSetLastError(ERROR_INVALID_INDEX);
                    goto GetWindowLongExit;
                }
                RtlCopyMemory(&Ret, (PUCHAR)(Window + 1) + Index, Size);
                goto GetWindowLongExit;
            }

            switch (Index)
            {
                case GWL_EXSTYLE: Ret = (LONG)Window->ExStyle; break;
                case GWL_STYLE: Ret = (LONG)Window->style; break;
                case GWLP_ID: Ret = (LONG)Window->IDMenu; break;
                case GWLP_HINSTANCE: Ret = (LONG_PTR)Window->hModule; break;
                case GWLP_USERDATA: Ret = Window->dwUserData; break;
                case GWLP_WNDPROC:
                    if (Window->head.pti->ppi != PsGetCurrentProcessWin32Process())
                    {
                        EngSetLastError(ERROR_ACCESS_DENIED);
                        break;
                    }
                    Ret = (LONG_PTR)IntGetWindowProc(Window, Ansi);
                    break;
                case GWLP_HWNDPARENT:
                    RelatedWindow = Window->spwndParent;
                    if (!RelatedWindow || UserHMGetHandle(RelatedWindow) == IntGetDesktopWindow())
                        RelatedWindow = Window->spwndOwner;
                    Ret = RelatedWindow ? (LONG_PTR)UserHMGetHandle(RelatedWindow) : 0;
                    break;
                default:
                    EngSetLastError(ERROR_INVALID_INDEX);
                    break;
            }

GetWindowLongExit:
            UserLeave();
            return (DWORD)Ret;
        }

        case HWNDPARAM_ROUTINE_KILLSYSTEMTIMER:
        {
            DWORD ret;

            UserEnterExclusive();
            ret = IntKillTimer(UserGetWindowObject(hWnd), (UINT_PTR)Param, TRUE);
            UserLeave();
            return ret;
        }

        case HWNDPARAM_ROUTINE_SETWNDCONTEXTHLPID:
        {
            PWND Window;

            UserEnterExclusive();
            if (!(Window = UserGetWindowObject(hWnd)))
            {
                UserLeave();
                return FALSE;
            }

            if (Param)
                UserSetProp(Window, gpsi->atomContextHelpIdProp, (HANDLE)Param, TRUE);
            else
                UserRemoveProp(Window, gpsi->atomContextHelpIdProp, TRUE);

            UserLeave();
            return TRUE;
        }

        case HWNDPARAM_ROUTINE_SETDIALOGPOINTER:
        {
            PWND pWnd;
            USER_REFERENCE_ENTRY Ref;

            UserEnterExclusive();

            if (!(pWnd = UserGetWindowObject(hWnd)))
            {
                UserLeave();
                return 0;
            }
            UserRefObjectCo(pWnd, &Ref);

            if (pWnd->head.pti->ppi == PsGetCurrentProcessWin32Process() &&
                pWnd->cbwndExtra >= DLGWINDOWEXTRA &&
                !(pWnd->state & WNDS_SERVERSIDEWINDOWPROC))
            {
                pWnd->DialogPointer = (PVOID)Param;
                if (Param)
                {
                    if (!pWnd->fnid) pWnd->fnid = FNID_DIALOG;
                    pWnd->state |= WNDS_DIALOGWINDOW;
                }
                else
                {
                    pWnd->fnid |= FNID_DESTROY;
                    pWnd->state &= ~WNDS_DIALOGWINDOW;
                }
            }

            UserDerefObjectCo(pWnd);
            UserLeave();
            return 0;
        }

        case HWNDPARAM_ROUTINE_ROS_NOTIFYWINEVENT:
        {
            PWND pWnd;
            PNOTIFYEVENT pne;
            UserEnterExclusive();
            pne = (PNOTIFYEVENT)Param;
            if (hWnd)
                pWnd = UserGetWindowObject(hWnd);
            else
                pWnd = NULL;
            IntNotifyWinEvent(pne->event, pWnd, pne->idObject, pne->idChild, pne->flags);
            UserLeave();
            return 0;
        }

        case HWNDPARAM_ROUTINE_CLEARWINDOWSTATE:
        {
            PWND pWnd;
            UserEnterExclusive();
            pWnd = UserGetWindowObject(hWnd);
            if (pWnd) IntClearWindowState(pWnd, (UINT)Param);
            UserLeave();
            return 0;
        }

        case HWNDPARAM_ROUTINE_SETWINDOWSTATE:
        {
            PWND pWnd;
            UserEnterExclusive();
            pWnd = UserGetWindowObject(hWnd);
            if (pWnd) IntSetWindowState(pWnd, (UINT)Param);
            UserLeave();
            return 0;
        }
    }

    STUB;

    return 0;
}

DWORD
APIENTRY
NtUserCallHwndParamLock(
    HWND hWnd,
    DWORD_PTR Param,
    DWORD Routine)
{
    DWORD Ret = FALSE;
    PWND Window;
    USER_REFERENCE_ENTRY Ref;

    TRACE("Enter NtUserCallHwndParamLock\n");
    UserEnterExclusive();

    if (!(Window = UserGetWindowObject(hWnd)))
    {
        Ret = FALSE;
        goto Exit;
    }

    UserRefObjectCo(Window, &Ref);

    switch (Routine)
    {
        case TWOPARAM_ROUTINE_IMESHOWSTATUSCHANGE:
            Ret = IntBroadcastImeShowStatusChange(Window, !!Param);
            break;

        case TWOPARAM_ROUTINE_VALIDATERGN:
        {
            PREGION Rgn = REGION_LockRgn((HRGN)Param);
            Ret = (DWORD)co_UserRedrawWindow(Window, NULL, Rgn, RDW_VALIDATE);
            if (Rgn) REGION_UnlockRgn(Rgn);
            break;
        }
    }

    UserDerefObjectCo(Window);

Exit:

    TRACE("Leave NtUserCallHwndParamLock, ret=%lu\n", Ret);
    UserLeave();

    return Ret;
}

/* EOF */
