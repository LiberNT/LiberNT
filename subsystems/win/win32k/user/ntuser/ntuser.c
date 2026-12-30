/*
 *  COPYRIGHT:        See COPYING in the top level directory
 *  PROJECT:          ReactOS kernel
 *  PURPOSE:          ntuser init. and main funcs.
 *  FILE:             win32ss/user/ntuser/ntuser.c
 */

#include <win32k.h>
#include "drivers/wddm/wddm_bridge.h"
DBG_DEFAULT_CHANNEL(UserMisc);

BOOL FASTCALL RegisterControlAtoms(VOID);

/* GLOBALS ********************************************************************/

PPROCESSINFO gppiInputProvider = NULL;
static BOOLEAN gbGreInitialized = FALSE;
BOOL g_AlwaysDisplayVersion = FALSE;
USER_CRIT gUserCrit;
USER_DOMAIN_LOCK gUserDomainLocks[DLT_MAX];
ATOM AtomMessage;       // Window Message atom.
ATOM AtomWndObj;        // Window Object atom.
ATOM AtomLayer;         // Window Layer atom.
ATOM AtomFlashWndState; // Window Flash State atom.
ATOM AtomDisplayAffinity;
ATOM AtomIconSmall2;
ATOM AtomDDETrack;      // Window DDE Tracking atom.
ATOM AtomQOS;           // Window DDE Quality of Service atom.
HINSTANCE hModClient = NULL;
BOOL ClientPfnInit = FALSE;
ATOM gaGuiConsoleWndClass;
ATOM AtomImeLevel;
ATOM AtomTouchWindow;
ATOM AtomSnapQuarter;
ATOM AtomSnapPlace;
ATOM AtomDwmDarkMode;
ATOM AtomDwmSystemBackdropType;
ATOM AtomDwmUxthemeBackdropType;
ATOM AtomDwmMicaEffect;
ATOM AtomDwmBackdropOpacity;
ATOM AtomDwmBackdropColor;
ATOM AtomDwmBackdropColorization;
ATOM AtomDwmBackdropRegion;
ATOM AtomDwmContentBackdrop;
ATOM AtomDwmBackdropNcExtend;
ATOM AtomDwmBackdropNcExtendLeft;
ATOM AtomDwmBackdropNcExtendRight;
ATOM AtomDwmBackdropNcExtendBottom;
ATOM AtomDwmFrameAlpha;
ATOM AtomDwmOpaqueFramePaint;
ATOM AtomDwmResizeOnlyFrame;
ATOM AtomDwmCaptionClose;
ATOM AtomDwmCaptionMaximize;
ATOM AtomDwmCaptionMinimize;
ATOM AtomDwmCaptionRow;
ATOM AtomDwmCaptionState;
ATOM AtomDwmSheetOfGlass;
ATOM AtomDwmDirectPresent;
ATOM AtomDwmCornerRadius;
ATOM AtomDwmBackdropGlass;
ATOM AtomDwmCornerPreference;
ATOM AtomDwmThemedFrame;
ATOM AtomDwmNcRenderingPolicy;
ATOM AtomDwmCloak;
ATOM AtomDwmNcRtlLayout;
ATOM AtomDwmBorderColor;
ATOM AtomDwmCaptionColor;
ATOM AtomDwmTextColor;
ATOM AtomDwmTransition;
ATOM AtomDwmTransitionCurve;
ATOM AtomDwmTransitionProgress;
ATOM AtomDwmOpenTransition;
ATOM AtomDwmOpenTransitionCurve;
ATOM AtomDwmMenuTransition;
ATOM AtomDwmMenuTransitionCurve;
ATOM AtomDwmCompositionHold;
ATOM AtomDwmShellHold;
ATOM AtomDwmAnimationScale;
ATOM AtomDwmWallpaperDim;
ATOM AtomDwmGlassClip;
ATOM AtomDwmCloseTransition;
ATOM AtomDwmCloseTransitionCurve;
ATOM AtomDwmCloseTransitionProgress;
ATOM AtomDwmTransitionFromLT;
ATOM AtomDwmTransitionFromRB;
ATOM AtomDwmBackgroundEffect;

/* PRIVATE FUNCTIONS **********************************************************/

static const PCWSTR PredefinedGlobalAtoms[] =
{
    L"StdExit",
    L"StdNewDocument",
    L"StdOpenDocument",
    L"StdEditDocument",
    L"StdNewfromTemplate",
    L"StdCloseDocument",
    L"StdShowItem",
    L"StdDoVerbItem",
    L"System",
    L"OLEsystem",
    L"StdDocumentName",
    L"Protocols",
    L"Topics",
    L"Formats",
    L"Status",
    L"EditEnvItems",
    L"True",
    L"False",
    L"Change",
    L"Save",
    L"Close",
    L"MSDraw",
    L"CC32SubclassInfo",
};

static const PCWSTR PredefinedUserAtoms[] =
{
    L"USER32",
    L"ObjectLink",
    L"OwnerLink",
    L"Native",
    L"Binary",
    L"FileName",
    L"FileNameW",
    L"NetworkName",
    L"DataObject",
    L"Embedded Object",
    L"Embed Source",
    L"Custom Link Source",
    L"Link Source",
    L"Object Descriptor",
    L"Link Source Descriptor",
    L"OleDraw",
    L"PBrush",
    L"MSDraw",
    L"Ole Private Data",
    L"Screen Picture",
    L"OleClipboardPersistOnFlush",
    L"MoreOlePrivateData",
};

static const PCWSTR PrivatePropertyNames[] =
{
    L"LiberNT.Dwm.ImmersiveDarkMode",
    L"LiberNT.Dwm.NcRenderingPolicy",
    L"LiberNT.Dwm.TransitionsDisabled",
    L"LiberNT.Dwm.AllowNcPaint",
    L"LiberNT.Dwm.NcRtlLayout",
    L"LiberNT.Dwm.ForceIconicRepresentation",
    L"LiberNT.Dwm.HasIconicBitmap",
    L"LiberNT.Dwm.DisallowPeek",
    L"LiberNT.Dwm.ExcludedFromPeek",
    DWM_PROP_CLOAK,
    L"LiberNT.Dwm.FreezeRepresentation",
    L"LiberNT.Dwm.PassiveUpdateMode",
    L"LiberNT.Dwm.UseHostBackdropBrush",
    L"LiberNT.Dwm.BorderColor",
    L"LiberNT.Dwm.CaptionColor",
    L"LiberNT.Dwm.TextColor",
    L"LiberNT.Dwm.MicaEffect",
    DWM_PROP_SYSTEM_BACKDROP_TYPE,
    DWM_PROP_UXTHEME_BACKDROP_TYPE,
    DWM_PROP_BACKDROP_OPACITY,
    DWM_PROP_BACKDROP_COLOR,
    DWM_PROP_BACKDROP_COLORIZATION,
    DWM_PROP_BACKDROP_REGION,
    DWM_PROP_CONTENT_BACKDROP,
    DWM_PROP_BACKDROP_NC_EXTEND,
    DWM_PROP_BACKDROP_NC_EXTEND_LEFT,
    DWM_PROP_BACKDROP_NC_EXTEND_RIGHT,
    DWM_PROP_BACKDROP_NC_EXTEND_BOTTOM,
    DWM_PROP_FRAME_ALPHA,
    DWM_PROP_OPAQUE_FRAME_PAINT,
    DWM_PROP_RESIZE_ONLY_FRAME,
    DWM_PROP_CAPTION_CLOSE,
    DWM_PROP_CAPTION_MAXIMIZE,
    DWM_PROP_CAPTION_MINIMIZE,
    DWM_PROP_CAPTION_ROW,
    DWM_PROP_CAPTION_STATE,
    DWM_PROP_SHEET_OF_GLASS,
    DWM_PROP_FRAME_EXTEND_TOP,
    DWM_PROP_CORNER_RADIUS,
    DWM_PROP_BACKDROP_GLASS,
    DWM_PROP_WINDOW_CORNER_PREFERENCE,
    DWM_PROP_THEMED_FRAME,
    DWM_PROP_TRANSITION,
    DWM_PROP_TRANSITION_FROM_LT,
    DWM_PROP_TRANSITION_FROM_RB,
    DWM_PROP_TRANSITION_CURVE,
    DWM_PROP_TRANSITION_PROGRESS,
    DWM_PROP_OPEN_TRANSITION,
    DWM_PROP_OPEN_TRANSITION_CURVE,
    DWM_PROP_MENU_TRANSITION,
    DWM_PROP_MENU_TRANSITION_CURVE,
    DWM_PROP_COMPOSITION_HOLD,
    DWM_PROP_SHELL_HOLD,
    DWM_PROP_ANIMATION_SCALE,
    DWM_PROP_WALLPAPER_DIM,
    DWM_PROP_GLASS_CLIP,
    DWM_PROP_CLOSE_TRANSITION,
    DWM_PROP_CLOSE_TRANSITION_CURVE,
    DWM_PROP_CLOSE_TRANSITION_PROGRESS,
    DWM_PROP_BACKGROUND_EFFECT,
    DWM_PROP_GPU_OUTPUT,
    DWM_PROP_DIRECT_PRESENT,
};

static ATOM PrivatePropertyAtoms[RTL_NUMBER_OF(PrivatePropertyNames)];

static
ATOM FASTCALL
IntAddUserPropertyAtom(PCWSTR AtomName)
{
    RTL_ATOM Atom = 0;
    NTSTATUS Status;

    Status = NtAddAtom((PWSTR)AtomName,
                       (ULONG)(wcslen(AtomName) * sizeof(WCHAR)),
                       &Atom);
    if (!NT_SUCCESS(Status))
        ERR("Failed to add USER property atom %S, Status 0x%08lx\n",
            AtomName,
            Status);

    return Atom;
}

static
NTSTATUS FASTCALL
InitUserAtoms(VOID)
{
    ULONG i;

    /* Initialize the public and USER-private well-known atom namespaces. */
    for (i = 0; i < RTL_NUMBER_OF(PredefinedGlobalAtoms); i++)
        IntAddUserPropertyAtom(PredefinedGlobalAtoms[i]);

    for (i = 0; i < RTL_NUMBER_OF(PredefinedUserAtoms); i++)
        IntAddGlobalAtom((PWSTR)PredefinedUserAtoms[i], TRUE);

    RegisterControlAtoms();

    gpsi->atomSysClass[ICLS_MENU]      = 32768;
    gpsi->atomSysClass[ICLS_DESKTOP]   = 32769;
    gpsi->atomSysClass[ICLS_DIALOG]    = 32770;
    gpsi->atomSysClass[ICLS_SWITCH]    = 32771;
    gpsi->atomSysClass[ICLS_ICONTITLE] = 32772;
    gpsi->atomSysClass[ICLS_TOOLTIPS]  = 32774;

    /* System Message Atom */
    AtomMessage = IntAddGlobalAtom(L"Message", TRUE);
    gpsi->atomSysClass[ICLS_HWNDMESSAGE] = AtomMessage;

    /* System Context Help Id Atom */
    gpsi->atomContextHelpIdProp = IntAddGlobalAtom(L"SysCH", TRUE);

    gpsi->atomIconSmProp = IntAddGlobalAtom(L"SysICS", TRUE);
    gpsi->atomIconProp   = IntAddGlobalAtom(L"SysIC", TRUE);

    gpsi->atomFrostedWindowProp = IntAddGlobalAtom(L"SysFrostedWindow", TRUE);

    AtomDDETrack = IntAddGlobalAtom(L"SysDT", TRUE);
    AtomQOS      = IntAddGlobalAtom(L"SysQOS", TRUE);
    AtomImeLevel = IntAddGlobalAtom(L"SysIMEL", TRUE);
    AtomTouchWindow = IntAddGlobalAtom(L"LiberNT.TouchWindow", TRUE);
    AtomSnapQuarter = IntAddGlobalAtom(L"LiberNT.SnapQuarter", TRUE);
    AtomSnapPlace = IntAddGlobalAtom(L"LiberNT.SnapPlace", TRUE);
    AtomDwmDarkMode = IntAddUserPropertyAtom(L"LiberNT.Dwm.ImmersiveDarkMode");
    AtomDwmSystemBackdropType = IntAddUserPropertyAtom(DWM_PROP_SYSTEM_BACKDROP_TYPE);
    AtomDwmUxthemeBackdropType = IntAddUserPropertyAtom(DWM_PROP_UXTHEME_BACKDROP_TYPE);
    AtomDwmMicaEffect = IntAddUserPropertyAtom(DWM_PROP_MICA_EFFECT);
    AtomDwmBackdropOpacity = IntAddUserPropertyAtom(DWM_PROP_BACKDROP_OPACITY);
    AtomDwmBackdropColor = IntAddUserPropertyAtom(DWM_PROP_BACKDROP_COLOR);
    AtomDwmBackdropColorization = IntAddUserPropertyAtom(
        DWM_PROP_BACKDROP_COLORIZATION);
    AtomDwmBackdropRegion = IntAddUserPropertyAtom(DWM_PROP_BACKDROP_REGION);
    AtomDwmContentBackdrop = IntAddUserPropertyAtom(DWM_PROP_CONTENT_BACKDROP);
    AtomDwmBackdropNcExtend = IntAddUserPropertyAtom(
        DWM_PROP_BACKDROP_NC_EXTEND);
    AtomDwmBackdropNcExtendLeft = IntAddUserPropertyAtom(
        DWM_PROP_BACKDROP_NC_EXTEND_LEFT);
    AtomDwmBackdropNcExtendRight = IntAddUserPropertyAtom(DWM_PROP_BACKDROP_NC_EXTEND_RIGHT);
    AtomDwmBackdropNcExtendBottom = IntAddUserPropertyAtom(DWM_PROP_BACKDROP_NC_EXTEND_BOTTOM);
    AtomDwmFrameAlpha = IntAddUserPropertyAtom(DWM_PROP_FRAME_ALPHA);
    AtomDwmOpaqueFramePaint = IntAddUserPropertyAtom(DWM_PROP_OPAQUE_FRAME_PAINT);
    AtomDwmResizeOnlyFrame = IntAddUserPropertyAtom(DWM_PROP_RESIZE_ONLY_FRAME);
    AtomDwmCaptionClose = IntAddUserPropertyAtom(DWM_PROP_CAPTION_CLOSE);
    AtomDwmCaptionMaximize = IntAddUserPropertyAtom(DWM_PROP_CAPTION_MAXIMIZE);
    AtomDwmCaptionMinimize = IntAddUserPropertyAtom(DWM_PROP_CAPTION_MINIMIZE);
    AtomDwmCaptionRow = IntAddUserPropertyAtom(DWM_PROP_CAPTION_ROW);
    AtomDwmCaptionState = IntAddUserPropertyAtom(DWM_PROP_CAPTION_STATE);
    AtomDwmSheetOfGlass = IntAddUserPropertyAtom(DWM_PROP_SHEET_OF_GLASS);
    AtomDwmDirectPresent = IntAddUserPropertyAtom(DWM_PROP_DIRECT_PRESENT);
    AtomDwmCornerRadius = IntAddUserPropertyAtom(DWM_PROP_CORNER_RADIUS);
    AtomDwmBackdropGlass = IntAddUserPropertyAtom(DWM_PROP_BACKDROP_GLASS);
    AtomDwmCornerPreference = IntAddUserPropertyAtom(DWM_PROP_WINDOW_CORNER_PREFERENCE);
    AtomDwmThemedFrame = IntAddUserPropertyAtom(DWM_PROP_THEMED_FRAME);
    AtomDwmNcRenderingPolicy = IntAddUserPropertyAtom(DWM_PROP_NC_RENDERING_POLICY);
    AtomDwmCloak = IntAddUserPropertyAtom(DWM_PROP_CLOAK);
    AtomDwmNcRtlLayout = IntAddUserPropertyAtom(DWM_PROP_NC_RTL_LAYOUT);
    AtomDwmBorderColor = IntAddUserPropertyAtom(DWM_PROP_BORDER_COLOR);
    AtomDwmCaptionColor = IntAddUserPropertyAtom(DWM_PROP_CAPTION_COLOR);
    AtomDwmTextColor = IntAddUserPropertyAtom(DWM_PROP_TEXT_COLOR);
    AtomDwmTransition = IntAddUserPropertyAtom(DWM_PROP_TRANSITION);
    AtomDwmTransitionCurve = IntAddUserPropertyAtom(DWM_PROP_TRANSITION_CURVE);
    AtomDwmTransitionProgress = IntAddUserPropertyAtom(DWM_PROP_TRANSITION_PROGRESS);
    AtomDwmOpenTransition = IntAddUserPropertyAtom(DWM_PROP_OPEN_TRANSITION);
    AtomDwmOpenTransitionCurve = IntAddUserPropertyAtom(DWM_PROP_OPEN_TRANSITION_CURVE);
    AtomDwmMenuTransition = IntAddUserPropertyAtom(DWM_PROP_MENU_TRANSITION);
    AtomDwmMenuTransitionCurve = IntAddUserPropertyAtom(DWM_PROP_MENU_TRANSITION_CURVE);
    AtomDwmCompositionHold = IntAddUserPropertyAtom(DWM_PROP_COMPOSITION_HOLD);
    AtomDwmShellHold = IntAddUserPropertyAtom(DWM_PROP_SHELL_HOLD);
    AtomDwmAnimationScale = IntAddUserPropertyAtom(DWM_PROP_ANIMATION_SCALE);
    AtomDwmWallpaperDim = IntAddUserPropertyAtom(DWM_PROP_WALLPAPER_DIM);
    AtomDwmGlassClip = IntAddUserPropertyAtom(DWM_PROP_GLASS_CLIP);
    AtomDwmCloseTransition = IntAddUserPropertyAtom(DWM_PROP_CLOSE_TRANSITION);
    AtomDwmCloseTransitionCurve = IntAddUserPropertyAtom(DWM_PROP_CLOSE_TRANSITION_CURVE);
    AtomDwmCloseTransitionProgress = IntAddUserPropertyAtom(DWM_PROP_CLOSE_TRANSITION_PROGRESS);
    AtomDwmTransitionFromLT = IntAddUserPropertyAtom(DWM_PROP_TRANSITION_FROM_LT);
    AtomDwmTransitionFromRB = IntAddUserPropertyAtom(DWM_PROP_TRANSITION_FROM_RB);
    AtomDwmBackgroundEffect = IntAddUserPropertyAtom(DWM_PROP_BACKGROUND_EFFECT);

    for (i = 0; i < RTL_NUMBER_OF(PrivatePropertyNames); i++)
        PrivatePropertyAtoms[i] = IntAddUserPropertyAtom(PrivatePropertyNames[i]);

    AtomWndObj = IntAddGlobalAtom(L"SysWNDO", TRUE);
    AtomLayer = IntAddGlobalAtom(L"SysLayer", TRUE);
    AtomFlashWndState = IntAddGlobalAtom(L"FlashWState", TRUE);
    AtomDisplayAffinity = IntAddGlobalAtom(L"SysDisplayAffinity", TRUE);
    AtomIconSmall2 = IntAddGlobalAtom(L"SysICS2", TRUE);

    return STATUS_SUCCESS;
}

/* FUNCTIONS ******************************************************************/

BOOLEAN
FASTCALL
IntIsPrivatePropertyAtom(_In_ ATOM Atom)
{
    ULONG i;

    if (!Atom)
        return FALSE;

    for (i = 0; i < RTL_NUMBER_OF(PrivatePropertyAtoms); i++)
    {
        if (PrivatePropertyAtoms[i] == Atom)
            return TRUE;
    }
    return FALSE;
}

CODE_SEG("INIT")
NTSTATUS
NTAPI
InitUserImpl(VOID)
{
    NTSTATUS Status;
    HKEY hKey;

    if (!UserCreateHandleTable())
    {
        ERR("Failed creating handle table\n");
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Status = InitSessionImpl();
    if (!NT_SUCCESS(Status))
    {
        ERR("Error init session impl.\n");
        return Status;
    }

    InitUserAtoms();

    Status = RegOpenKey(L"\\Registry\\Machine\\Software\\Microsoft\\Windows NT\\CurrentVersion\\Windows",
                        &hKey);
    if (NT_SUCCESS(Status))
    {
        DWORD dwValue = 0;
        RegReadDWORD(hKey, L"DisplayVersion", &dwValue);
        g_AlwaysDisplayVersion = !!dwValue;
        if (RegReadDWORD(hKey, L"USERProcessHandleQuota", &dwValue) &&
            dwValue >= USER_PROCESS_HANDLE_QUOTA_MIN && dwValue <= USER_PROCESS_HANDLE_QUOTA_MAX)
        {
            gUserProcessHandleQuota = dwValue;
        }
        ZwClose(hKey);
    }

    InitSysParams();

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
UserInitialize(VOID)
{
    static const DWORD wPattern55AA[] = /* 32 bit aligned */
    { 0x55555555, 0xaaaaaaaa, 0x55555555, 0xaaaaaaaa,
      0x55555555, 0xaaaaaaaa, 0x55555555, 0xaaaaaaaa };
    HBITMAP hPattern55AABitmap = NULL;
    NTSTATUS Status;

    NT_ASSERT(PsGetCurrentThreadWin32Thread() != NULL);

// Create Event for Disconnect Desktop.

    Status = UserCreateWinstaDirectory();
    if (!NT_SUCCESS(Status)) return Status;

    EngpRegisterAdapterNotification();

    /* Initialize the Video */
    Status = InitVideo();
    if (!NT_SUCCESS(Status))
    {
        /* We failed, bugcheck */
        KeBugCheckEx(VIDEO_DRIVER_INIT_FAILURE, Status, 0, 0, USER_VERSION);
    }

// {
//     DrvInitConsole.
//     DrvChangeDisplaySettings.
//     Update Shared Device Caps.
//     Initialize User Screen.
// }

// Set Global SERVERINFO Error flags.
// Load Resources.

    NtUserUpdatePerUserSystemParameters(0, TRUE);

    if (gpsi->hbrGray == NULL)
    {
        hPattern55AABitmap = GreCreateBitmap(8, 8, 1, 1, (LPBYTE)wPattern55AA);
        if (hPattern55AABitmap == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;

        gpsi->hbrGray = IntGdiCreatePatternBrush(hPattern55AABitmap);

        if (gpsi->hbrGray == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
    }

    return STATUS_SUCCESS;
}

/*
 * Called from usersrv.
 */
NTSTATUS
APIENTRY
NtUserInitialize(
    DWORD  dwWinVersion,
    HANDLE hPowerRequestEvent,
    HANDLE hMediaRequestEvent)
{
    NTSTATUS Status;
    PUSER_SESSION Session;
    ULONG ConsoleId;

    TRACE("Enter NtUserInitialize(%lx, %p, %p)\n",
          dwWinVersion, hPowerRequestEvent, hMediaRequestEvent);

    /* Check if we are already initialized */
    Session = UserGetCurrentSession();
    if (Session && Session->CsrProcess)
        return STATUS_UNSUCCESSFUL;

    /* Check Windows USER subsystem version */
    if (dwWinVersion != USER_VERSION)
    {
        /* No match, bugcheck */
        KeBugCheckEx(WIN32K_INIT_OR_RIT_FAILURE, 0, 0, dwWinVersion, USER_VERSION);
    }

    /* Acquire exclusive lock */
    UserEnterExclusive();

    Status = UserCreateSession(PsGetCurrentProcessSessionId(), &Session);
    if (!NT_SUCCESS(Status))
    {
        UserLeave();
        return Status;
    }
    if (Session->CsrProcess)
    {
        UserLeave();
        return STATUS_UNSUCCESSFUL;
    }

    /* Save the EPROCESS of CSRSS */
    InitCsrProcess(Session);

    /* Initialize various GDI stuff (DirectX, fonts, language ID etc.) */
    if (!gbGreInitialized)
    {
        if (!InitializeGreCSRSS())
        {
            UserLeave();
            return STATUS_UNSUCCESSFUL;
        }
        gbGreInitialized = TRUE;
    }

    UserLeave();
    Status = WddmHandOverStartSession(&((PPROCESSINFO)PsGetCurrentProcessWin32Process())->DxgProcess);
    UserEnterExclusive();
    if (!NT_SUCCESS(Status))
        ERR("The graphics kernel did not start the session: 0x%08lx\n", Status);

    /* Every session's CSRSS delivers the power callouts of the windows and services in that session */
    Status = IntInitWin32PowerManagement(hPowerRequestEvent);
    if (!NT_SUCCESS(Status))
    {
        UserLeave();
        return Status;
    }

    if (Session->SessionId == 0 || gpDisplaySession)
    {
        Status = UserCreateWinstaDirectory();
        UserLeave();
        return Status;
    }

    WritePointerRelease((PVOID volatile *)&gpDisplaySession, Session);

    /* A session started while another one owns the console comes up without the physical display and input */
    ConsoleId = RtlGetActiveConsoleId();
    gbConsoleSession = (ConsoleId == 0 || ConsoleId == Session->SessionId);

// Initialize Media Change (use hMediaRequestEvent).

    /* Initialize USER */
    Status = UserInitialize();
    if (NT_SUCCESS(Status) && gbConsoleSession)
        RtlSetActiveConsoleId(Session->SessionId);

    /* Return */
    UserLeave();
    return Status;
}


/*
RETURN
   True if current thread owns the lock (possibly shared)
*/
VOID FASTCALL UserInitCrit(VOID)
{
    ExInitializePushLock(&gUserCrit.Lock);
}

BOOL FASTCALL UserIsEnteredExclusive(VOID)
{
    return gUserCrit.OwnerExclusive == KeGetCurrentThread();
}

BOOL FASTCALL UserIsEnteredShared(VOID)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

    return !UserIsEnteredExclusive() && pti && pti->cSharedCrit != 0;
}

BOOL FASTCALL UserIsEntered(VOID)
{
    return UserIsEnteredExclusive() || UserIsEnteredShared();
}

VOID FASTCALL CleanupUserImpl(VOID)
{
}

VOID FASTCALL UserEnterShared(VOID)
{
    PTHREADINFO pti;

    if (gUserCrit.OwnerExclusive == KeGetCurrentThread())
    {
        gUserCrit.RecursionExclusive++;
        return;
    }
    pti = PsGetCurrentThreadWin32Thread();
    if (!pti)
    {
        UserEnterExclusive();
        return;
    }
    if (pti->cSharedCrit)
    {
        pti->cSharedCrit++;
        return;
    }
    KeEnterCriticalRegion();
    ExfAcquirePushLockShared(&gUserCrit.Lock);
    InterlockedExchange(&gUserCrit.HandoffPending, 0);
    pti->cSharedCrit = 1;
}

static VOID FASTCALL UserCritWaitHandoff(PKTHREAD Thread)
{
    LARGE_INTEGER Freq, Now;
    LONGLONG Deadline;

    Now = KeQueryPerformanceCounter(&Freq);
    Deadline = Now.QuadPart + Freq.QuadPart / 20000;
    while (gUserCrit.HandoffPending && gUserCrit.LastOwner == Thread)
    {
        YieldProcessor();
        Now = KeQueryPerformanceCounter(NULL);
        if (Now.QuadPart >= Deadline)
            break;
    }
}

VOID FASTCALL UserEnterExclusive(VOID)
{
    PKTHREAD Thread = KeGetCurrentThread();

    ASSERT_NOGDILOCKS();
    if (gUserCrit.OwnerExclusive == Thread)
    {
        gUserCrit.RecursionExclusive++;
        return;
    }
    ASSERT(!UserIsEnteredShared());
    if (gUserCrit.HandoffPending && gUserCrit.LastOwner == Thread)
        UserCritWaitHandoff(Thread);
    KeEnterCriticalRegion();
    ExfAcquirePushLockExclusive(&gUserCrit.Lock);
    InterlockedExchange(&gUserCrit.HandoffPending, 0);
    gUserCrit.OwnerExclusive = Thread;
    gUserCrit.RecursionExclusive = 1;
}

VOID FASTCALL UserLeave(VOID)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

    ASSERT_NOGDILOCKS();
    ASSERT(UserIsEntered());
    if (gUserCrit.OwnerExclusive == KeGetCurrentThread())
    {
        if (--gUserCrit.RecursionExclusive)
            return;
        gUserCrit.OwnerExclusive = NULL;
        gUserCrit.LastOwner = KeGetCurrentThread();
        if (gUserCrit.Lock.Waiting)
            InterlockedExchange(&gUserCrit.HandoffPending, 1);
        ExfReleasePushLockExclusive(&gUserCrit.Lock);
        KeLeaveCriticalRegion();
    }
    else
    {
        ASSERT(pti && pti->cSharedCrit);
        if (--pti->cSharedCrit)
            return;
        ExfReleasePushLockShared(&gUserCrit.Lock);
        KeLeaveCriticalRegion();
    }

    if (pti && pti->DeferredFreeList.Next && !UserIsEntered())
        UserProcessDeferredFrees(pti);
}

VOID FASTCALL UserLeaveCo(VOID)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

    if (pti)
    {
        ULONG Depth = pti->cCritDispositionDepth++;

        if (Depth < sizeof(ULONG_PTR) * 8)
        {
            if (UserIsEnteredExclusive())
                pti->ulCritDisposition |= ((ULONG_PTR)1 << Depth);
            else
                pti->ulCritDisposition &= ~((ULONG_PTR)1 << Depth);
        }
    }
    UserLeave();
}

VOID FASTCALL UserEnterCo(VOID)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
    BOOL Exclusive = TRUE;

    if (pti && pti->cCritDispositionDepth)
    {
        ULONG Depth = --pti->cCritDispositionDepth;

        if (Depth < sizeof(ULONG_PTR) * 8)
            Exclusive = (pti->ulCritDisposition >> Depth) & 1;
    }
    if (Exclusive)
        UserEnterExclusive();
    else
        UserEnterShared();
}

VOID FASTCALL UserInitDomainLocks(VOID)
{
    ULONG i;

    for (i = 0; i < DLT_MAX; i++)
    {
        ExInitializePushLock(&gUserDomainLocks[i].Lock);
        gUserDomainLocks[i].OwnerExclusive = NULL;
        gUserDomainLocks[i].RecursionExclusive = 0;
    }
}

BOOLEAN FASTCALL UserDomainLockExclusive(USER_DOMAIN_LOCK_TYPE Type)
{
    PUSER_DOMAIN_LOCK pLock = &gUserDomainLocks[Type];
    PKTHREAD Thread = KeGetCurrentThread();

    if (UserIsEnteredExclusive())
        return FALSE;
    if (pLock->OwnerExclusive == Thread)
    {
        pLock->RecursionExclusive++;
        return TRUE;
    }
    ExfAcquirePushLockExclusive(&pLock->Lock);
    pLock->OwnerExclusive = Thread;
    pLock->RecursionExclusive = 1;
    return TRUE;
}

VOID FASTCALL UserDomainUnlockExclusive(USER_DOMAIN_LOCK_TYPE Type, BOOLEAN Entered)
{
    PUSER_DOMAIN_LOCK pLock = &gUserDomainLocks[Type];

    if (!Entered)
        return;

    ASSERT(pLock->OwnerExclusive == KeGetCurrentThread());
    if (--pLock->RecursionExclusive)
        return;
    pLock->OwnerExclusive = NULL;
    ExfReleasePushLockExclusive(&pLock->Lock);
}

BOOLEAN FASTCALL UserDomainLockShared(USER_DOMAIN_LOCK_TYPE Type)
{
    PUSER_DOMAIN_LOCK pLock = &gUserDomainLocks[Type];

    if (UserIsEnteredExclusive())
        return FALSE;
    if (pLock->OwnerExclusive == KeGetCurrentThread())
        return FALSE;
    ExfAcquirePushLockShared(&pLock->Lock);
    return TRUE;
}

VOID FASTCALL UserDomainUnlockShared(USER_DOMAIN_LOCK_TYPE Type, BOOLEAN Acquired)
{
    PUSER_DOMAIN_LOCK pLock = &gUserDomainLocks[Type];

    if (!Acquired)
        return;

    ExfReleasePushLockShared(&pLock->Lock);
}

/* EOF */
