#pragma once

typedef enum _USER_DOMAIN_LOCK_TYPE
{
    DLT_HANDLEMANAGER,
    DLT_ASYNCKEYSTATE,
    DLT_QUEUE,
    DLT_POST,
    DLT_HOOK,
    DLT_WINEVENT,
    DLT_DESKTOP,
    DLT_THREADINFO,
    DLT_FOREGROUND,
    DLT_MAX
} USER_DOMAIN_LOCK_TYPE;

typedef struct _USER_DOMAIN_LOCK
{
    EX_PUSH_LOCK Lock;
    PKTHREAD OwnerExclusive;
    ULONG RecursionExclusive;
} USER_DOMAIN_LOCK, *PUSER_DOMAIN_LOCK;

typedef VOID (*TL_FN_FREE)(PVOID);

/* Thread Lock structure */
typedef struct _TL
{
    struct _TL* next;
    PVOID pobj;
    TL_FN_FREE pfnFree;
} TL, *PTL;

extern PSERVERINFO gpsi;
WNDPROC FASTCALL IntGetClientProc(USHORT FnId, BOOL Ansi);
#define gptiCurrent ((PTHREADINFO)PsGetCurrentThreadWin32Thread())
extern PPROCESSINFO gppiList;
extern PPROCESSINFO ppiScrnSaver;
extern PPROCESSINFO gppiInputProvider;
extern BOOL g_AlwaysDisplayVersion;
extern ATOM gaGuiConsoleWndClass;
extern ATOM AtomDDETrack;
extern ATOM AtomQOS;
extern ATOM AtomImeLevel;
extern ATOM AtomTouchWindow;
extern ATOM AtomSnapQuarter;
extern ATOM AtomSnapPlace;
extern ATOM AtomDwmDarkMode;
extern ATOM AtomDwmSystemBackdropType;
extern ATOM AtomDwmUxthemeBackdropType;
extern ATOM AtomDwmMicaEffect;
extern ATOM AtomDwmBackdropOpacity;
extern ATOM AtomDwmBackdropColor;
extern ATOM AtomDwmBackdropColorization;
extern ATOM AtomDwmBackdropRegion;
extern ATOM AtomDwmContentBackdrop;
extern ATOM AtomDwmBackdropNcExtend;
extern ATOM AtomDwmBackdropNcExtendLeft;
extern ATOM AtomDwmBackdropNcExtendRight;
extern ATOM AtomDwmBackdropNcExtendBottom;
extern ATOM AtomDwmFrameAlpha;
extern ATOM AtomDwmOpaqueFramePaint;
extern ATOM AtomDwmResizeOnlyFrame;
extern ATOM AtomDwmCaptionClose;
extern ATOM AtomDwmCaptionMaximize;
extern ATOM AtomDwmCaptionMinimize;
extern ATOM AtomDwmCaptionRow;
extern ATOM AtomDwmCaptionState;
extern ATOM AtomDwmSheetOfGlass;
extern ATOM AtomDwmDirectPresent;
extern ATOM AtomDwmCornerRadius;
extern ATOM AtomDwmBackdropGlass;
extern ATOM AtomDwmCornerPreference;
extern ATOM AtomDwmThemedFrame;
extern ATOM AtomDwmNcRenderingPolicy;
extern ATOM AtomDwmCloak;
extern ATOM AtomDwmNcRtlLayout;
extern ATOM AtomDwmBorderColor;
extern ATOM AtomDwmCaptionColor;
extern ATOM AtomDwmTextColor;
extern ATOM AtomDwmTransition;
extern ATOM AtomDwmTransitionCurve;
extern ATOM AtomDwmTransitionProgress;
extern ATOM AtomDwmOpenTransition;
extern ATOM AtomDwmOpenTransitionCurve;
extern ATOM AtomDwmMenuTransition;
extern ATOM AtomDwmMenuTransitionCurve;
extern ATOM AtomDwmCompositionHold;
extern ATOM AtomDwmShellHold;
extern ATOM AtomDwmAnimationScale;
extern ATOM AtomDwmWallpaperDim;
extern ATOM AtomDwmGlassClip;
extern ATOM AtomDwmCloseTransition;
extern ATOM AtomDwmCloseTransitionCurve;
extern ATOM AtomDwmCloseTransitionProgress;
extern ATOM AtomDwmTransitionFromLT;
extern ATOM AtomDwmTransitionFromRB;
extern ATOM AtomDwmBackgroundEffect;
BOOLEAN FASTCALL IntIsPrivatePropertyAtom(_In_ ATOM Atom);
typedef struct _USER_CRIT
{
    EX_PUSH_LOCK Lock;
    PKTHREAD OwnerExclusive;
    ULONG RecursionExclusive;
    PKTHREAD LastOwner;
    volatile LONG HandoffPending;
} USER_CRIT, *PUSER_CRIT;

extern USER_CRIT gUserCrit;
VOID FASTCALL UserInitCrit(VOID);

CODE_SEG("INIT") NTSTATUS NTAPI InitUserImpl(VOID);
VOID FASTCALL CleanupUserImpl(VOID);
VOID FASTCALL UserEnterShared(VOID);
VOID FASTCALL UserEnterExclusive(VOID);
VOID FASTCALL UserLeave(VOID);
BOOL FASTCALL UserIsEntered(VOID);
BOOL FASTCALL UserIsEnteredExclusive(VOID);
BOOL FASTCALL UserIsEnteredShared(VOID);
VOID FASTCALL UserEnterCo(VOID);
VOID FASTCALL UserLeaveCo(VOID);
VOID FASTCALL UserInitDomainLocks(VOID);
BOOLEAN FASTCALL UserDomainLockExclusive(USER_DOMAIN_LOCK_TYPE Type);
VOID FASTCALL UserDomainUnlockExclusive(USER_DOMAIN_LOCK_TYPE Type, BOOLEAN Entered);
BOOLEAN FASTCALL UserDomainLockShared(USER_DOMAIN_LOCK_TYPE Type);
VOID FASTCALL UserDomainUnlockShared(USER_DOMAIN_LOCK_TYPE Type, BOOLEAN Acquired);
DWORD FASTCALL UserGetLanguageToggle(_In_ LPCWSTR pszType, _In_ DWORD dwDefaultValue);

_Success_(return != FALSE)
BOOL
NTAPI
RegReadUserSetting(
    _In_z_ PCWSTR pwszKeyName,
    _In_z_ PCWSTR pwszValueName,
    _In_ ULONG ulType,
    _Out_writes_bytes_(cjDataSize) _When_(ulType == REG_SZ, _Post_z_) PVOID pvData,
    _In_ ULONG cjDataSize);

_Success_(return != FALSE)
BOOL
NTAPI
RegWriteUserSetting(
    _In_z_ PCWSTR pwszKeyName,
    _In_z_ PCWSTR pwszValueName,
    _In_ ULONG ulType,
    _In_reads_bytes_(cjDataSize) const VOID *pvData,
    _In_ ULONG cjDataSize);

PGRAPHICS_DEVICE
NTAPI
InitDisplayDriver(
    IN PWSTR pwszDeviceName,
    IN PWSTR pwszRegKey);

VOID
NTAPI
UserQueueDisplayConfigurationUpdate(VOID);

VOID
NTAPI
co_UserProcessDisplayConfigurationUpdate(VOID);

VOID
NTAPI
UserQueueDisplayDetach(VOID);

VOID
UserForgetDepartedWindow(
    _In_ HWND hwnd);

BOOL
UserGetDepartedRect(
    _In_ PWND pWnd,
    _Out_ PRECTL prcl);

VOID
UserPlaceDepartedWindow(
    _In_ PWND pWnd,
    _Inout_ PRECTL prcl);

BOOL
co_UserReturnWindowToMonitor(
    _In_ PWND pWnd);

/* EOF */
